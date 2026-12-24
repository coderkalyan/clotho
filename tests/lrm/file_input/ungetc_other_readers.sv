// 21.3.4.1: $ungetc inserts the character into the buffer of the descriptor, so
// $fscanf and $fgets read it too.
module top;
  integer fd, code, n;
  string s;
  initial begin
    fd = $fopen("file_input_ungetc_other_readers.txt", "w");
    $fwrite(fd, "23 x");
    $fclose(fd);
    fd = $fopen("file_input_ungetc_other_readers.txt", "r");
    code = $fgetc(fd);
    code = $ungetc("7", fd);
    code = $fscanf(fd, "%d", n);
    $display("fscanf %0d", n);
    code = $fgetc(fd);
    code = $ungetc("Y", fd);
    code = $fgets(s, fd);
    $display("fgets %0d %s", code, s);
    $fclose(fd);
  end
endmodule
