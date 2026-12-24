// 21.3.4.4: $fread into an unpacked union reads its first member, even when
// another member is larger.
module top;
  typedef union { logic [15:0] h; logic [31:0] w; } either_t;
  integer fd, code;
  either_t u;
  initial begin
    fd = $fopen("file_input_fread_union.txt", "wb");
    $fwrite(fd, "ABCD");
    $fclose(fd);
    fd = $fopen("file_input_fread_union.txt", "rb");
    code = $fread(u, fd); $display("%0d %h", code, u.h);
    code = $fgetc(fd);    $display("next %c", code);
    $fclose(fd);
  end
endmodule
