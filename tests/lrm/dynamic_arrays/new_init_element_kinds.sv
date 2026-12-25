// 7.5.1, 7.6: initialization copies elements of every kind by value, a class handle as a
// handle, and pads with the default of the element type.
module test;
  class item;
    int id;
  endclass
  logic [99:0] w[];
  logic [99:0] we[];
  logic [99:0] v;
  string s[];
  string se[];
  real r[];
  real re[];
  item c[];
  item ce[];
  item first;
  initial begin
    v = 100'd5;
    v[99] = 1'bx;
    v[70] = 1'bz;
    w = new[2];
    w[0] = v;
    w[1] = 100'd1;
    we = new[3](w);
    w[0] = 100'd0;
    $display("wide %b %b %b", we[0] === v, we[1] === 100'd1, we[2] === 100'bx);
    s = new[2];
    s[1] = "ab";
    se = new[3](s);
    s[1] = "cd";
    $display("string [%s] [%s]", se[1], se[2]);
    r = new[2];
    r[1] = 1.5;
    re = new[3](r);
    r[1] = 2.5;
    $display("real %.1f %.1f", re[1], re[2]);
    c = new[2];
    c[1] = new;
    first = c[1];
    ce = new[3](c);
    c[1] = new;
    $display("class %b %b", ce[1] == first, ce[2] == null);
  end
endmodule
