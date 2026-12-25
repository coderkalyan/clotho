// 21.3.4.1: a character pushed back after EOF was detected is still returned by
// the next $fgetc.
module top;
  integer fd, code;
  initial begin
    fd = $fopen("file_input_ungetc_at_eof.txt", "w");
    $fwrite(fd, "a");
    $fclose(fd);
    fd = $fopen("file_input_ungetc_at_eof.txt", "r");
    code = $fgetc(fd);       $display("read %0d", code);
    code = $fgetc(fd);       $display("read %0d", code);
    code = $ungetc("Z", fd); $display("ungetc %0d", code);
    code = $fgetc(fd);       $display("read %0d", code);
    code = $fgetc(fd);       $display("read %0d", code);
    $fclose(fd);
  end
endmodule
