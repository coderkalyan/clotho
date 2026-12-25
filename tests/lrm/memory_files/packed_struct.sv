// 21.4.1: a packed structure is read as the vector equivalent to it.
module test;
  typedef struct packed {
    logic [3:0] tag;
    logic [11:0] value;
  } word_t;
  word_t mem [0:1];
  int fd;
  initial begin
    fd = $fopen("memory_files_packed_struct.txt", "w");
    $fdisplay(fd, "1234 5678");
    $fclose(fd);
    $readmemh("memory_files_packed_struct.txt", mem);
    for (int i = 0; i <= 1; i++)
      $display("mem[%0d].tag=%h mem[%0d].value=%h", i, mem[i].tag, i, mem[i].value);
  end
endmodule
