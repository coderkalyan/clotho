// 21.3.4.4: $fread fills an integral variable of any width from its most
// significant byte. 100 bits take 13 bytes; the 4 bits that do not fit are
// truncated, and the next byte stays in the file.
module top;
  integer fd, code;
  logic [99:0] v;
  initial begin
    fd = $fopen("file_input_fread_integral.txt", "wb");
    $fwrite(fd, "ABCDEFGHIJKLMN");
    $fclose(fd);
    fd = $fopen("file_input_fread_integral.txt", "rb");
    code = $fread(v, fd); $display("%0d %h", code, v);
    code = $fgetc(fd);    $display("next %c", code);
    $fclose(fd);
  end
endmodule
