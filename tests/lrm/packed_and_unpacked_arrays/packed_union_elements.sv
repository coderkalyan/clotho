module top;
  typedef union packed {
    logic [7:0] w;
    logic [1:0][3:0] n;
  } view_t;
  view_t [1:0] v;
  initial begin
    v = 16'hABCD;
    $display("%h %h %h", v[1].w, v[1].n[0], v[0].n[1]);
    v[1].n[0] = 4'h7;
    $display("%h", v);
  end
endmodule
