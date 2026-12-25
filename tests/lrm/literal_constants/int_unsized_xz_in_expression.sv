// 5.7.1: the x or z extension reaches the size of the expression that contains
// the literal: an operator, or another context like an assignment (10.8).
module sink (input logic [39:0] p);
endmodule

module t;
  typedef logic [39:0] vec_t;
  logic pick = 1;
  logic [39:0] v;
  sink u (.p('hz3));

  function automatic logic [39:0] pass(logic [39:0] a);
    return a;
  endfunction

  function automatic logic [39:0] all_z();
    return 'bz;
  endfunction

  initial begin
    $display("compared %b", 40'hzzzzzzzzzz === 'bz);
    v = pick ? 'bx : 40'h0;
    $display("selected %h", v);
    v = 'hx3 | 40'h0;
    $display("or %h", v);
    $display("cast %h", vec_t'('hz3));
    $display("argument %h", pass('bx));
    $display("returned %h", all_z());
    #1 $display("port %h", u.p);
  end
endmodule
