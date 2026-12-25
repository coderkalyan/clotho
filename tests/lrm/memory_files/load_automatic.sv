// 21.4: an array local to an automatic task or function may be loaded, z
// digits included.
module test;
  int fd;

  task automatic in_task();
    logic [7:0] mem [0:1];
    $readmemh("memory_files_load_automatic.txt", mem);
    $display("task: %h %h", mem[0], mem[1]);
  endtask

  function automatic void in_function();
    logic [7:0] mem [0:1];
    $readmemh("memory_files_load_automatic.txt", mem);
    $display("function: %h %h", mem[0], mem[1]);
  endfunction

  initial begin
    fd = $fopen("memory_files_load_automatic.txt", "w");
    $fdisplay(fd, "1z 22");
    $fclose(fd);
    in_task();
    in_function();
  end
endmodule
