// 21.4: a file with more words than the range gives a warning, and loading
// stops at the finish address.
module test;
  logic [7:0] mem [0:7] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_too_many_words.txt", "w");
    $fdisplay(fd, "11 22 33 44");
    $fclose(fd);
    $readmemh("memory_files_too_many_words.txt", mem, 2, 4);
    for (int i = 1; i <= 6; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
