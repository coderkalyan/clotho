// 21.4.1: for an enumerated index the addresses in the file are the numeric
// values of the names, not their positions.
module test;
  typedef enum {LOW = 2, MID = 5, HIGH = 10} index_t;
  logic [7:0] mem [index_t];
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_enum_index.txt", "w");
    $fdisplay(fd, "@a aa");
    $fdisplay(fd, "@2 22");
    $fclose(fd);
    $readmemh("memory_files_assoc_enum_index.txt", mem);
    $display("elements %0d", mem.num());
    $display("LOW %h", mem[LOW]);
    $display("MID exists %0d", mem.exists(MID));
    $display("HIGH %h", mem[HIGH]);
  end
endmodule
