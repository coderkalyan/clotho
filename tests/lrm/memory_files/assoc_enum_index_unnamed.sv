// 21.4.1, 21.4.2: for an enumerated index, a file address that no name has is
// an error that ends the load.
module test;
  typedef enum {LOW = 2, MID = 5, HIGH = 10} index_t;
  logic [7:0] mem [index_t];
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_enum_index_unnamed.txt", "w");
    $fdisplay(fd, "@2 22");
    $fdisplay(fd, "@3 33");
    $fdisplay(fd, "@5 55");
    $fclose(fd);
    $readmemh("memory_files_assoc_enum_index_unnamed.txt", mem);
    $display("elements %0d", mem.num());
    foreach (mem[i]) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
