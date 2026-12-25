// 21.4, 5.7.1: x and z, in either case, are hexadecimal digits that set four
// bits.
module test;
  logic [15:0] mem [0:1];
  int fd;
  initial begin
    fd = $fopen("memory_files_hex_x_z.txt", "w");
    $fdisplay(fd, "1x2z 3X4Z");
    $fclose(fd);
    $readmemh("memory_files_hex_x_z.txt", mem);
    for (int i = 0; i <= 1; i++) $display("mem[%0d]=%b", i, mem[i]);
  end
endmodule
