// 21.4.2: an x digit is not the value of any name of a 2-state enumeration, even if
// one has the value 0: an error that ends the reading before the number is stored.
module test;
  typedef enum {IDLE = 0, RUN = 1} state_t;
  state_t mem [0:2] = '{default: RUN};
  int fd;
  initial begin
    fd = $fopen("memory_files_read_enum_unknown.txt", "w");
    $fdisplay(fd, "0 x 0");
    $fclose(fd);
    $readmemh("memory_files_read_enum_unknown.txt", mem);
    $display("%0d %0d %0d", mem[0], mem[1], mem[2]);
  end
endmodule
