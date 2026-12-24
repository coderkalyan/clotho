// 21.3.4.1: $fgetc returns the next byte, and EOF (-1) differs from byte 0xFF.
module top;
  integer fd, c;
  initial begin
    fd = $fopen("file_input_fgetc_bytes.txt", "wb");
    $fwrite(fd, "%c%c%c%c", 8'h41, 8'h00, 8'hff, 8'h0a);
    $fclose(fd);
    fd = $fopen("file_input_fgetc_bytes.txt", "rb");
    c = $fgetc(fd); $display("letter %0d", c);
    c = $fgetc(fd); $display("zero byte %0d", c);
    c = $fgetc(fd); $display("0xff byte %0d", c);
    c = $fgetc(fd); $display("newline %0d", c);
    c = $fgetc(fd); $display("end %0d", c);
    $fclose(fd);
  end
endmodule
