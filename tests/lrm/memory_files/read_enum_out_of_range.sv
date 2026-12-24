// 21.4.2: a number out of range for the enumeration is an error that ends the
// reading. 9 does not fit the 3-bit base type, though its low bits are ONE.
module test;
  typedef enum bit [2:0] {ONE = 1, TWO = 2, THREE = 3} name_t;
  name_t mem [0:3] = '{default: THREE};
  int fd;
  initial begin
    fd = $fopen("memory_files_read_enum_out_of_range.txt", "w");
    $fdisplay(fd, "1 9 2 2");
    $fclose(fd);
    $readmemh("memory_files_read_enum_out_of_range.txt", mem);
    $display("before the bad number: %0d", mem[0]);
    $display("after the bad number: %0d %0d", mem[2], mem[3]);
  end
endmodule
