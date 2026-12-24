// 11.8.1, 11.5, 7.4.1: elements, members, properties and function results are
// operands of their own declared type, not bit-selects or part-selects. An
// element of a packed array is signed only if its named type is.
module test;
  typedef logic signed [3:0] s4;
  class holder;
    byte v = -8'sd1;
  endclass
  byte arr [2];
  byte que [$];
  struct packed { byte hi; byte lo; } p;
  struct { byte v; } us;
  logic signed [1:0][3:0] pa = 8'hff;
  s4 [1:0] pt = 8'hff;
  holder h;
  logic [15:0] r;
  function automatic byte minus_one();
    return -8'sd1;
  endfunction
  initial begin
    arr[0] = -8'sd1;
    que.push_back(-8'sd1);
    p = 16'h00ff;
    us.v = -8'sd1;
    h = new;
    r = arr[0];
    $display("unpacked array element %h", r);
    r = que[0];
    $display("queue element %h", r);
    r = p.lo;
    $display("packed member %h", r);
    r = us.v;
    $display("unpacked member %h", r);
    r = h.v;
    $display("class property %h", r);
    r = minus_one();
    $display("function result %h", r);
    r = pa;
    $display("signed packed array %h", r);
    r = pa[0];
    $display("its element %h", r);
    r = pt;
    $display("packed array of a signed type %h", r);
    r = pt[0];
    $display("its element %h", r);
  end
endmodule
