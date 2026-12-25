// 21.3.8: after EOF was detected, $rewind, $fseek and $ungetc make $feof zero
// again.
module top;
  integer fd, code;
  initial begin
    fd = $fopen("file_input_feof_cleared.txt", "w");
    $fwrite(fd, "a");
    $fclose(fd);
    fd = $fopen("file_input_feof_cleared.txt", "r");
    code = $fgetc(fd);
    code = $fgetc(fd);
    code = $feof(fd);        $display("at end %0d", code != 0);
    code = $rewind(fd);
    code = $feof(fd);        $display("rewind %0d", code != 0);
    code = $fgetc(fd);
    code = $fgetc(fd);
    code = $fseek(fd, 0, 0);
    code = $feof(fd);        $display("fseek %0d", code != 0);
    code = $fgetc(fd);
    code = $fgetc(fd);
    code = $ungetc("a", fd);
    code = $feof(fd);        $display("ungetc %0d", code != 0);
    $fclose(fd);
  end
endmodule
