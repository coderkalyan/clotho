// 21.4: an array that is a member of an unpacked structure is loaded without
// touching the members beside it.
module test;
  struct {
    logic [7:0] head;
    logic [7:0] mem [0:1];
    logic [7:0] tail;
  } s;
  int fd;
  initial begin
    fd = $fopen("memory_files_load_struct_member.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    s.head = 8'haa;
    s.tail = 8'hbb;
    $readmemh("memory_files_load_struct_member.txt", s.mem);
    $display("%h, %h %h, %h", s.head, s.mem[0], s.mem[1], s.tail);
  end
endmodule
