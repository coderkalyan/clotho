// 21.4.2, 6.19.4: a number that no name of the enumeration has is out of
// range, even between two that are named: an error that ends the reading.
module test;
  typedef enum {ONE = 1, TWO = 2, FIVE = 5} name_t;
  name_t mem [0:3] = '{default: FIVE};
  int fd;
  initial begin
    fd = $fopen("memory_files_read_enum_unnamed.txt", "w");
    $fdisplay(fd, "1 3 2 2");
    $fclose(fd);
    $readmemh("memory_files_read_enum_unnamed.txt", mem);
    $display("before the bad number: %0d", mem[0]);
    $display("after the bad number: %0d %0d", mem[2], mem[3]);
  end
endmodule
