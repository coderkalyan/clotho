// 21.4, 5.7.1: x and z work as in source text, so a number whose leftmost
// digit is x or z is extended with it.
module test;
  logic [11:0] mem [0:3];
  int fd;
  initial begin
    fd = $fopen("memory_files_short_numbers_x_z.txt", "w");
    $fdisplay(fd, "x 3x z3 0z3");
    $fclose(fd);
    $readmemh("memory_files_short_numbers_x_z.txt", mem);
    for (int i = 0; i <= 3; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
