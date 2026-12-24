// 21.4, 5.7.1: a number may be wider than any machine integer, with x and z
// digits, and a short one is extended over the whole word.
module test;
  logic [99:0] mem [0:3];
  int fd;
  initial begin
    fd = $fopen("memory_files_wide_words.txt", "w");
    $fdisplay(fd, "f123456789abcdef012345678");
    $fdisplay(fd, "1000000000000000000000000");
    $fdisplay(fd, "z00000000xxxxxxxx1234567z");
    $fdisplay(fd, "x5");
    $fclose(fd);
    $readmemh("memory_files_wide_words.txt", mem);
    for (int i = 0; i <= 3; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
