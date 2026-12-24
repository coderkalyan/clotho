// 11.4.1, 11.4.2, 7.2.1: the member is read and written with its own type, bit, inside a
// structure whose other member is logic, so an x read from it or assigned to it is 0.
module t;
  struct packed { logic [3:0] a; bit [3:0] b; } s;
  int n;
  initial begin
    s = 8'hx2;
    n = s.b++;
    $display("postfix %h %0d", s, n);
    ++s.b;
    $display("prefix %h", s);
    s.b += 2;
    $display("compound %h", s);
    s = 8'hxx;
    n = s.b++;
    $display("from x %h %0d", s, n);
    s = 8'hx2;
    s.b += 4'bxxxx;
    $display("plus x %h", s);
  end
endmodule
