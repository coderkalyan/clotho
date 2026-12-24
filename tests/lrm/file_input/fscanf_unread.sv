// 21.3.4.3: the character that ends a conversion stays in the file, and so does
// trailing white space unless a directive matches it.
module top;
  integer fd, code, n;
  string s;
  initial begin
    fd = $fopen("file_input_fscanf_unread.txt", "w");
    $fwrite(fd, "12abc\n34\n 5");
    $fclose(fd);
    fd = $fopen("file_input_fscanf_unread.txt", "r");
    code = $fscanf(fd, "%d", n);  $display("number %0d", n);
    code = $ftell(fd);            $display("position %0d", code);
    code = $fgetc(fd);            $display("next %0d", code);
    code = $fscanf(fd, "%s", s);  $display("string %s", s);
    code = $fgetc(fd);            $display("next %0d", code);
    code = $fscanf(fd, "%d ", n); $display("number %0d", n);
    code = $fgetc(fd);            $display("next %0d", code);
    $fclose(fd);
  end
endmodule
