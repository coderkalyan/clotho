// 21.4: the lowest address may be negative.
module test;
  logic [7:0] mem [-2:1];
  int fd;
  initial begin
    fd = $fopen("memory_files_negative_bounds.txt", "w");
    $fdisplay(fd, "11 22 33 44");
    $fclose(fd);
    $readmemh("memory_files_negative_bounds.txt", mem);
    for (int i = -2; i <= 1; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
