// 21.4: the file name and the addresses are expressions, evaluated at each
// call of one statement. The address 200 is unsigned in eight bits.
module test;
  logic [7:0] mem [0:255];
  int fd;

  task load(input string name, input logic [7:0] from, input logic [7:0] to);
    mem = '{default: 8'hee};
    $readmemh(name, mem, from, to);
  endtask

  initial begin
    fd = $fopen("memory_files_load_from_task.txt", "w");
    $fdisplay(fd, "11 22 33");
    $fclose(fd);
    fd = $fopen("memory_files_load_from_task_one.txt", "w");
    $fdisplay(fd, "44");
    $fclose(fd);
    load("memory_files_load_from_task.txt", 2, 4);
    $display("2 to 4: %h %h %h %h %h", mem[1], mem[2], mem[3], mem[4], mem[5]);
    load("memory_files_load_from_task.txt", 12, 10);
    $display("12 to 10: %h %h %h %h %h", mem[13], mem[12], mem[11], mem[10], mem[9]);
    load("memory_files_load_from_task.txt", 200, 202);
    $display("200 to 202: %h %h %h %h %h",
             mem[199], mem[200], mem[201], mem[202], mem[203]);
    load("memory_files_load_from_task_one.txt", 20, 20);
    $display("20 to 20: %h %h %h", mem[19], mem[20], mem[21]);
  end
endmodule
