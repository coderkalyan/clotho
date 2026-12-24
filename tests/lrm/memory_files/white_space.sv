// 21.4: spaces, newlines, tabs and formfeeds all separate numbers.
module test;
  logic [7:0] mem [0:4];
  int fd;
  initial begin
    fd = $fopen("memory_files_white_space.txt", "w");
    $fwrite(fd, "  11 22\t33\f44\n\n55\n");
    $fclose(fd);
    $readmemh("memory_files_white_space.txt", mem);
    for (int i = 0; i <= 4; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
