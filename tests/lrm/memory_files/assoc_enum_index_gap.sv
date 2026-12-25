// 21.4, 21.4.1: after a number the address goes up by one, not to the next name of
// the enumerated index. No name is 3, so that is an error that ends the load.
module test;
  typedef enum {LOW = 2, HIGH = 5} index_t;
  logic [7:0] mem [index_t];
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_enum_index_gap.txt", "w");
    $fdisplay(fd, "@2 22 33");
    $fclose(fd);
    $readmemh("memory_files_assoc_enum_index_gap.txt", mem);
    $display("elements %0d", mem.num());
    foreach (mem[i]) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
