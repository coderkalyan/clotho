// 21.4: the word count is compared with the range start through finish, not
// with the size of the memory, so three words here are the right number.
module test;
  logic [7:0] mem [0:5] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_start_finish.txt", "w");
    $fdisplay(fd, "11 22 33");
    $fclose(fd);
    $readmemh("memory_files_start_finish.txt", mem, 1, 3);
    for (int i = 0; i <= 5; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
