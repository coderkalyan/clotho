// 21.4.2: the numbers in the file are the numeric values of the enumeration's
// names, not their positions.
module test;
  typedef enum {ALPHA = 1, BETA = 0, GAMMA = 18} name_t;
  name_t mem [0:2];
  int fd;
  initial begin
    fd = $fopen("memory_files_read_enum.txt", "w");
    $fdisplay(fd, "12 0 1");
    $fclose(fd);
    $readmemh("memory_files_read_enum.txt", mem);
    for (int i = 0; i <= 2; i++) $display("mem[%0d]=%s", i, mem[i].name());
  end
endmodule
