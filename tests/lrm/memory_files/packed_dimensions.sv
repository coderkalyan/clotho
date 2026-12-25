// 21.4.1, 21.4.3: a word with several packed dimensions is one number of all
// its bits, the leftmost packed element first.
module test;
  logic [0:1][7:0] mem [0:1];
  int fd;
  initial begin
    fd = $fopen("memory_files_packed_dimensions.txt", "w");
    $fdisplay(fd, "1234 5678");
    $fclose(fd);
    $readmemh("memory_files_packed_dimensions.txt", mem);
    for (int i = 0; i <= 1; i++)
      $display("mem[%0d][0]=%h mem[%0d][1]=%h", i, mem[i][0], i, mem[i][1]);
  end
endmodule
