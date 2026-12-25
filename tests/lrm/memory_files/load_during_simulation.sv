// 21.4: a load may run at any time, and reads the file as it is then.
module test;
  logic [7:0] mem [0:1];
  int fd;
  initial begin
    fd = $fopen("memory_files_load_during_simulation.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    $readmemh("memory_files_load_during_simulation.txt", mem);
    $display("first load: %h %h", mem[0], mem[1]);
    #5;
    fd = $fopen("memory_files_load_during_simulation.txt", "w");
    $fdisplay(fd, "33 44");
    $fclose(fd);
    $readmemh("memory_files_load_during_simulation.txt", mem);
    $display("second load: %h %h", mem[0], mem[1]);
  end
endmodule
