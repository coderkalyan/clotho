// 21.3.4.3 with 21.2.1.1: %u and %z read an unpacked structure member by member,
// each member in units of 32 bits, and count it as one item.
module top;
  typedef struct { logic [7:0] a; logic [31:0] b; } rec_t;
  integer fd, code;
  rec_t r;
  initial begin
    fd = $fopen("file_input_scan_u_struct.txt", "wb");
    $fwrite(fd, "AAAABBBB");
    $fwrite(fd, "AAAA!!!!ZZZZ<<<<");
    $fclose(fd);
    fd = $fopen("file_input_scan_u_struct.txt", "rb");
    code = $fscanf(fd, "%u", r); $display("u %0d %h %h", code, r.a, r.b);
    code = $fseek(fd, 8, 0);
    code = $fscanf(fd, "%z", r); $display("z %0d %b %b", code, r.a, r.b);
    $fclose(fd);
  end
endmodule
