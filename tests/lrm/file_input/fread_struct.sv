// 21.3.4.4: $fread into an unpacked structure reads each member by itself, in
// declaration order: 4 bits take one byte and 9 bits take two.
module top;
  typedef struct { logic [3:0] a; logic [8:0] b; } rec_t;
  integer fd, code;
  rec_t r;
  initial begin
    fd = $fopen("file_input_fread_struct.txt", "wb");
    $fwrite(fd, "AaB");  // 41 61 42
    $fclose(fd);
    fd = $fopen("file_input_fread_struct.txt", "rb");
    code = $fread(r, fd);
    $display("%0d %h %h", code, r.a, r.b);
    $fclose(fd);
  end
endmodule
