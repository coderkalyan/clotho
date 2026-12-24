// 21.3.4.2, 21.3.4.3: a line and a %s field have no maximum length; a string
// variable holds any number of characters (6.16).
module top;
  integer fd, code, i;
  string s;
  initial begin
    fd = $fopen("file_input_fgets_long.txt", "w");
    for (i = 0; i < 5000; i = i + 1) $fwrite(fd, "x");
    $fwrite(fd, "\n");
    $fclose(fd);
    fd = $fopen("file_input_fgets_long.txt", "r");
    code = $fgets(s, fd);        $display("fgets %0d %0d", code, s.len());
    code = $rewind(fd);
    code = $fscanf(fd, "%s", s); $display("fscanf %0d %0d", code, s.len());
    code = $fgetc(fd);           $display("next %0d", code);
    $fclose(fd);
  end
endmodule
