// 5.7.1: an integer literal is a vector of type logic with range [n-1:0], signed
// if the literal is. A variable of its type starts as x and shows all of these.
module t;
  var type(4'sd1) v;
  initial begin
    $display("initial %b", v);
    v = 4'b1000;
    $display("bits 3 and 0 %b %b", v[3], v[0]);
    $display("negative %b", v < 0);
  end
endmodule
