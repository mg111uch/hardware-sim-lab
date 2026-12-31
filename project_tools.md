## Project specific tool usage commands

- **Make Codebase_atlas:** `cd /home/manigupt/Hello/Agentic_Unit_PIE/codebase/atlas_output && conda run -n myenv python -m codebase_atlas.main --project-dir /home/manigupt/Hello/hardware_sim_lab/codebase --output-dir /home/manigupt/Hello/hardware_sim_lab`

- **Add markers:** `cd /home/manigupt/Hello/Agentic_Unit_PIE/codebase/agent_tools/atlas_tools && python add_markers.py --md_file /home/manigupt/Hello/hardware_sim_lab/codefiles_map.md --project_path "/home/manigupt/Hello/hardware_sim_lab"`

- **Codebase size:** `cd /home/manigupt/Hello/Agentic_Unit_PIE/codebase/agent_tools/atlas_tools && conda run -n myenv python codebase_size.py --directory /home/manigupt/Hello/hardware_sim_lab --extensions .py .yaml --output-file /home/manigupt/Hello/hardware_sim_lab/codefiles_map.md --start-marker "## Codebase size" --end-marker "## End Codebase size"`

- **Make directory:** 
`cd /home/manigupt/Hello/Agentic_Unit_PIE/codebase/agent_tools/atlas_tools && conda run -n myenv python make_directree.py --reverse --base_path /home/manigupt/Hello/hardware_sim_lab --md_file /home/manigupt/Hello/hardware_sim_lab/codefiles_map.md --start_marker '### FILE_MAP Tree' --end_marker '### End Tree'`

- **Copy Content:** `cd /home/manigupt/Hello/Agentic_Unit_PIE/codebase/agent_tools/atlas_tools && conda run -n myenv python copyContent.py --mode dump --md_file /home/manigupt/Hello/hardware_sim_lab/code_atlas.md --base_path /home/manigupt/Hello/hardware_sim_lab --output_file /home/manigupt/Hello/hardware_sim_lab/generated_reports/code_dump.txt --start_marker '### FILE_MAP Tree' --end_marker '### End Tree'`

- **Count Tokens in file:** `cd /home/manigupt/Hello/Agentic_Unit_PIE/codebase/agent_tools/atlas_tools && conda run -n myenv python token_count.py /home/manigupt/Hello/hardware_sim_lab/agent_harness.md`

- **Check if file exists:** `cd /home/manigupt/Hello/Agentic_Unit_PIE/codebase/agent_tools/atlas_tools && conda run -n myenv python path_file_exists.py /home/manigupt/Hello/hardware_sim_lab/code_atlas.md`

- **Execute in order:** `cd /home/manigupt/Hello/Agentic_Unit_PIE/codebase/agent_tools/atlas_tools && python run_cmds.py /home/manigupt/Hello/hardware_sim_lab/project_tools.md "Add markers" "Codebase size" "Make directory" "Count Tokens in file" "Make Codebase_atlas" `