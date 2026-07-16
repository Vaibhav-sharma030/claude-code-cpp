#include <cstdlib>
#include <iostream>
#include <string>

#include <cpr/cpr.h>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

int main(int argc, char *argv[]) {
  std::string prompt;

  for (int i = 1; i < argc; i++) {
    if (std::string(argv[i]) == "-p" && i + 1 < argc) {
      prompt = argv[++i];
    }
  }

  if (prompt.empty()) {
    std::cerr << "Prompt must not be empty" << std::endl;
    return 1;
  }

  const char *api_key_env = std::getenv("OPENROUTER_API_KEY");
  const char *base_url_env = std::getenv("OPENROUTER_BASE_URL");

  std::string api_key = api_key_env ? api_key_env : "";
  std::string base_url =
      base_url_env ? base_url_env : "https://openrouter.ai/api/v1";

  if (api_key.empty()) {
    std::cerr << "OPENROUTER_API_KEY is not set" << std::endl;
    return 1;
  }

  json messages = json::array({{{"role", "user"}, {"content", prompt}}});

  json tools = json::array({
            {
                {"type", "function"},
                {"function", {
                    {"name", "Read"},
                    {"description", "Read and return the contents of a file"},
                    {"parameters", {
                        {"type", "object"},
                        {"properties", {
                            {"file_path", {
                                {"type", "string"},
                                {"description", "The path to the file to read"}
                            }}
                        }},
                        {"required", json::array({"file_path"})}
                    }}
                }}
            } ,
            {
                {"type", "function"},
                {"function", {
                    {"name", "Write"},
                    {"description", "Write content to a file"},
                    {"parameters", {
                        {"type", "object"},
                        {"properties", {
                            {"file_path", {
                                {"type", "string"},
                                {"description", "The path to the file to write"}
                            }},
                            {"content", {
                                {"type", "string"},
                                {"description", "The content to write to the file"}
                            }}
                        }},
                        {"required", json::array({"file_path", "content"})}
                    }}
                }}
            } , 
            {
                {"type", "function"},
                {"function", {
                    {"name", "Bash"},
                    {"description", "Execute a shell command"},
                    {"parameters", {
                        {"type", "object"},
                        {"properties", {
                            {"command", {
                                {"type", "string"},
                                {"description", "The command to execute"}
                            }}
                        }},
                        {"required", json::array({"command"})}
                    }}
                }}
            }
        });

  while (true) {
    json request_body{
        {"model", "anthropic/claude-haiku-4.5"},
        {"messages", messages},
        {"tools", tools},
    };

    cpr::Response response =
        cpr::Post(cpr::Url{base_url + "/chat/completions"},
                  cpr::Header{{"Authorization", "Bearer " + api_key},
                              {"Content-Type", "application/json"}},
                  cpr::Body{request_body.dump()});

    if (response.status_code != 200) {
      std::cerr << "HTTP error: " << response.status_code << std::endl;
      return 1;
    }

    json result = json::parse(response.text);

    if (!result.contains("choices") || result["choices"].empty()) {
      std::cerr << "No choices in response" << std::endl;
      return 1;
    }

    auto message = result["choices"][0]["message"];
    messages.push_back(message);

    if (message.contains("tool_calls") && !message["tool_calls"].empty()) {
      for (const auto &tool_call : message["tool_calls"]) {

        const auto &function = tool_call["function"];

        const std::string function_name =
            function["name"].get<std::string>();

        if (function_name != "Read" && function_name != "Write" && function_name != "Bash") {
            std::cerr << "Unsupported tool: "
                      << function_name << std::endl;
            return 1;
        }

        if(function_name == "Read"){
            // Parse JSON arguments
            json arguments = json::parse(function["arguments"].get<std::string>());

            const std::string file_path = arguments["file_path"].get<std::string>();

            // Open file
            std::ifstream file(file_path);

            if (!file) {
                std::cerr << "Could not read file: " << file_path << std::endl;
                return 1;
            }

            // Read entire file into a string
            std::string content{
                std::istreambuf_iterator<char>(file),
                std::istreambuf_iterator<char>()
            };

            // Append tool result to conversation
            messages.push_back({
                {"role", "tool"},
                {"tool_call_id", tool_call["id"].get<std::string>()},
                {"content", content},
            });
        }

        else if(function_name == "Write"){
            // Parse JSON arguments
            json arguments = json::parse(function["arguments"].get<std::string>());

            const std::string file_path = arguments["file_path"].get<std::string>();

            const std::string content = arguments["content"].get<std::string>();

            // outputs the file (if file not present , its created automatically . if presnet , is overwritten !!)
            std::ofstream file(file_path);

            if (!file) {
                std::cerr << "Could not write file: " << file_path << std::endl;
                return 1;
            }

            // inserts the content in the file
            file << content;

            // Append tool result to conversation
            messages.push_back({
                {"role", "tool"},
                {"tool_call_id", tool_call["id"].get<std::string>()},
                {"content", content},
            });
        }

        else if(function_name == "Bash"){
            // Parse JSON arguments
            json arguments = json::parse(function["arguments"].get<std::string>());

            const std::string command = arguments["command"].get<std::string>();

            std::string full_command = command + " 2>&1";

            // execute the command
            FILE* pipe = popen(full_command.c_str(), "r");

            if (!pipe) {
                std::cerr << "Failed to execute command\n";
                return 1;
            }

            char buffer[256];
            std::string output;

            while (fgets(buffer, sizeof(buffer), pipe) != nullptr) {
                output += buffer;
            }

            pclose(pipe);

            messages.push_back({
                {"role", "tool"},
                {"tool_call_id", tool_call["id"].get<std::string>()},
                {"content", output},
            });
        }

      }
    } else {
      std::cout << message["content"].get<std::string>();
      break;
    }

  }

  return 0;

}

  