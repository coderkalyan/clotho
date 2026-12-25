// 21.3.4.4, 21.4.1: $fread loads an associative array from address 0, whatever elements it
// has, or from the start address. It creates the elements that data reach, and no other.
module top;
  integer fd, code;
  byte a [int];
  byte b [int];
  initial begin
    fd = $fopen("file_input_fread_associative.txt", "wb");
    $fwrite(fd, "ABC");
    $fclose(fd);
    fd = $fopen("file_input_fread_associative.txt", "rb");
    a[-1] = 8'h2e;
    a[1] = 8'h2e;
    code = $fread(a, fd);
    $display("default %0d num %0d %c%c%c%c", code, a.num(), a[-1], a[0], a[1], a[2]);
    code = $rewind(fd);
    code = $fread(b, fd, 5, 2);
    $display("start and count %0d num %0d %c%c", code, b.num(), b[5], b[6]);
    code = $fgetc(fd);
    b.delete();
    code = $fread(b, fd);
    $display("no data %0d num %0d", code, b.num());
    $fclose(fd);
  end
endmodule
