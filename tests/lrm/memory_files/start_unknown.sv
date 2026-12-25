// 21.4: a start address with x bits is no address of the memory: an error, and
// nothing is loaded.
module test;
  logic [7:0] mem [0:3] = '{default: 8'hee};
  integer start;
  int fd;
  initial begin
    fd = $fopen("memory_files_start_unknown.txt", "w");
    $fdisplay(fd, "11 22 33 44");
    $fclose(fd);
    start = 'x;
    $readmemh("memory_files_start_unknown.txt", mem, start);
    for (int i = 0; i <= 3; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
