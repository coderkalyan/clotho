// 21.4, 21.3.4.4, 9.4.2: an array member is loaded in one element of an array of
// structures, which wakes what waits there; by $fread; and with x and z digits.
module test;
  typedef struct {
    int head;
    logic [7:0] mem [0:1];
    int tail;
  } rec_t;

  rec_t recs [0:1];
  rec_t one;
  struct {
    logic [3:0] mem [0:1];
  } narrow;
  int fd, code;

  initial begin
    #1;
    @(recs[1].mem[1]);
    $display("woke at %0d: %h", $time, recs[1].mem[1]);
  end

  initial begin
    fd = $fopen("memory_files_load_struct_member_kinds.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    fd = $fopen("memory_files_load_struct_member_kinds_z.txt", "w");
    $fdisplay(fd, "0x01 1zzz");
    $fclose(fd);
    fd = $fopen("memory_files_load_struct_member_kinds.bin", "wb");
    $fwrite(fd, "AB");
    $fclose(fd);
    foreach (recs[i]) begin
      recs[i].head = i + 1;
      recs[i].mem = '{default: 8'hee};
      recs[i].tail = i + 3;
    end
    one.head = 7;
    one.tail = 9;
    #2;
    $readmemh("memory_files_load_struct_member_kinds.txt", recs[1].mem);
    #1;
    foreach (recs[i])
      $display("element %0d: %0d, %h %h, %0d", i, recs[i].head, recs[i].mem[0], recs[i].mem[1],
               recs[i].tail);
    fd = $fopen("memory_files_load_struct_member_kinds.bin", "rb");
    code = $fread(one.mem, fd);
    $fclose(fd);
    $display("$fread %0d: %0d, %h %h, %0d", code, one.head, one.mem[0], one.mem[1], one.tail);
    $readmemb("memory_files_load_struct_member_kinds_z.txt", narrow.mem);
    $display("x and z: %b %b", narrow.mem[0], narrow.mem[1]);
  end
endmodule
