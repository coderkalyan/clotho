// 21.3.4.3 with 21.2.1.1: %u reads the first member of an unpacked union, even
// when another member is larger.
module top;
  typedef union { logic [7:0] h; logic [63:0] w; } either_t;
  integer fd, code;
  either_t u;
  initial begin
    fd = $fopen("file_input_scan_u_union.txt", "wb");
    $fwrite(fd, "AAAABBBB");
    $fclose(fd);
    fd = $fopen("file_input_scan_u_union.txt", "rb");
    code = $fscanf(fd, "%u", u); $display("%0d %h", code, u.h);
    code = $fgetc(fd);           $display("next %c", code);
    $fclose(fd);
  end
endmodule
