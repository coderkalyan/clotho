// itoa() and its relatives take a 4-state integer and write x and z bits as
// $display does.
module t;
  string s;
  integer i;
  initial begin
    i = 32'h1x;
    s.hextoa(i);
    $display("hex digit [%s]", s);
    i = 'x;
    s.hextoa(i);
    $display("hex all [%s]", s);
    s.itoa(i);
    $display("decimal all [%s]", s);
    i = 32'b1x;
    s.itoa(i);
    $display("decimal some [%s]", s);
    i = 4'b1x0z;
    s.bintoa(i);
    $display("binary [%s]", s);
  end
endmodule
