// 21.3.4.4 with 21.4: a slice, or one row of a multidimensional array, is loaded alone.
// The start is an index of the array, not an offset into the slice.
module top;
  integer fd, code;
  int i;
  logic [7:0] a [0:5];
  logic [7:0] b [0:1][0:3];

  task show(string label);
    $display("%s %0d %c%c%c%c%c%c", label, code, a[0], a[1], a[2], a[3], a[4], a[5]);
  endtask

  initial begin
    fd = $fopen("file_input_fread_slice.txt", "wb");
    $fwrite(fd, "ABCDEFG");
    $fclose(fd);
    fd = $fopen("file_input_fread_slice.txt", "rb");
    a = '{default: 8'h2e};
    code = $fread(a[2:4], fd);
    show("slice");
    code = $rewind(fd);
    i = 3;
    a = '{default: 8'h2e};
    code = $fread(a[i +: 2], fd);
    show("variable position");
    code = $rewind(fd);
    a = '{default: 8'h2e};
    code = $fread(a[1:4], fd, 2, 2);
    show("start and count");
    code = $rewind(fd);
    b = '{default: 8'h2e};
    code = $fread(b[1], fd);
    $display("row %0d %c%c%c%c %c%c%c%c", code, b[0][0], b[0][1], b[0][2], b[0][3],
             b[1][0], b[1][1], b[1][2], b[1][3]);
    $fclose(fd);
  end
endmodule
