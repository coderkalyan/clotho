// 21.3.4.4: a 9-bit word takes two bytes; the first holds the most significant
// part, and the bits that do not fit are truncated.
module top;
  integer fd, code;
  logic [8:0] m [0:1];
  initial begin
    fd = $fopen("file_input_fread_odd_width.txt", "wb");
    $fwrite(fd, "aBbC");  // 61 42 62 43
    $fclose(fd);
    fd = $fopen("file_input_fread_odd_width.txt", "rb");
    code = $fread(m, fd);
    $display("%0d %h %h", code, m[0], m[1]);
    $fclose(fd);
  end
endmodule
