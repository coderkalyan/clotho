// 21.4: the default start is the lowest address, not the left bound.
module test;
  logic [7:0] mem [6:3];
  int fd;
  initial begin
    fd = $fopen("memory_files_descending_bounds.txt", "w");
    $fdisplay(fd, "11 22 33 44");
    $fclose(fd);
    $readmemh("memory_files_descending_bounds.txt", mem);
    for (int i = 3; i <= 6; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
