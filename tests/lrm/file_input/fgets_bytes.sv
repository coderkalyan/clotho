// 21.3.4.2: $fgets fills an unpacked array of byte from its left bound; elements
// after shorter text become zero.
module top;
  integer fd, code;
  byte b [0:3];
  initial begin
    fd = $fopen("file_input_fgets_bytes.txt", "w");
    $fwrite(fd, "abcdef\n");
    $fclose(fd);
    fd = $fopen("file_input_fgets_bytes.txt", "r");
    code = $fgets(b, fd);
    $display("full %0d %h %h %h %h", code, b[0], b[1], b[2], b[3]);
    code = $fgets(b, fd);
    $display("short %0d %h %h %h %h", code, b[0], b[1], b[2], b[3]);
    $fclose(fd);
  end
endmodule
