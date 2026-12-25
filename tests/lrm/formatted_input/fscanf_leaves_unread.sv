// 21.3.4.3: the character that ends a number, trailing white space included, and
// the character that fails to match are left unread in the file.
module fscanf_leaves_unread;
  int fd;
  real a;
  integer code, c;
  initial begin
    fd = $fopen("fscanf_leaves_unread.tmp", "w");
    $fwrite(fd, "1.5;2.5\nq");
    $fclose(fd);
    fd = $fopen("fscanf_leaves_unread.tmp", "r");
    code = $fscanf(fd, "%f", a);
    c = $fgetc(fd);
    $display("semicolon: %0d %f %0d", code, a, c);
    code = $fscanf(fd, "%f", a);
    c = $fgetc(fd);
    $display("newline: %0d %f %0d", code, a, c);
    code = $fscanf(fd, "%f", a);
    c = $fgetc(fd);
    $display("no match: %0d %f %0d", code, a, c);
    $fclose(fd);
  end
endmodule
