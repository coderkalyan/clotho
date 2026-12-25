// 21.4: a file with fewer words than the range gives a warning, also when the
// range is descending, and the addresses it has no words for keep their values.
module test;
  logic [7:0] mem [0:7] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_too_few_words.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    $readmemh("memory_files_too_few_words.txt", mem, 5, 2);
    for (int i = 1; i <= 6; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
