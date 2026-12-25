// 21.3.4.3: in a file, byte 0xFF is a character with the value 255 and not EOF,
// and a null character is not white space: only $sscanf treats it so.
module top;
  integer fd, code, n, c;
  initial begin
    fd = $fopen("file_input_fscanf_byte_values.txt", "wb");
    $fwrite(fd, "%c%c5", 8'hff, 8'h00);
    $fclose(fd);
    fd = $fopen("file_input_fscanf_byte_values.txt", "rb");
    n = 99;
    code = $fscanf(fd, "%c", c); $display("0xff %0d %0d", code, c);
    code = $fscanf(fd, "%d", n); $display("null as d %0d %0d", code, n);
    code = $fscanf(fd, "%c", c); $display("null as c %0d %0d", code, c);
    code = $fscanf(fd, "%d", n); $display("digit %0d %0d", code, n);
    $fclose(fd);
  end
endmodule
