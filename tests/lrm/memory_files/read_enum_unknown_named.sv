// 21.4.2: a 4-state enumeration can have a name whose value is x, and that number is
// loaded like any other.
module test;
  typedef enum logic [1:0] {IDLE = 2'b00, UNK = 2'bxx} state_t;
  state_t mem [0:1] = '{IDLE, UNK};
  int fd;
  initial begin
    fd = $fopen("memory_files_read_enum_unknown_named.txt", "w");
    $fdisplay(fd, "xx 00");
    $fclose(fd);
    $readmemb("memory_files_read_enum_unknown_named.txt", mem);
    $display("%b %b", mem[0], mem[1]);
  end
endmodule
