// 5.7.1, 6.20.2: the x or z extension also applies to values computed at
// elaboration.
module holder #(parameter logic [39:0] P = 'bz) ();
endmodule

module t;
  function automatic logic [39:0] all_x();
    return 'bx;
  endfunction

  localparam logic [39:0] L = 'hx3;
  localparam logic [39:0] F = all_x();
  holder a ();
  holder #(.P('hx5)) b ();

  initial begin
    $display("localparam %h", L);
    $display("function %h", F);
    $display("default %h", a.P);
    $display("override %h", b.P);
  end
endmodule
