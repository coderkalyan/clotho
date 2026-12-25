// Through an invalid index of an array of strings, reads see "" and writes to
// a character or by a method do nothing.
module t;
  string a[2];
  int i;
  initial begin
    a[0] = "abc";
    a[1] = "def";
    i = 2;
    $display("read %0d", a[i][0]);
    $display("len %0d", a[i].len());
    a[i][0] = "X";
    $display("index [%s] [%s] [%s]", a[0], a[1], a[i]);
    a[i].itoa(5);
    $display("itoa [%s] [%s] [%s]", a[0], a[1], a[i]);
  end
endmodule
