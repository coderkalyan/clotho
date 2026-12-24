// 23.8 b): an upward name is resolved for each instance, from its own block and then outward.
module child;
  function void show_s();
    $display("s.v %0d", s.v);
  endfunction
  function void show_k();
    $display("k.w %0d", k.w);
  endfunction
endmodule

module top;
  if (1) begin : k
    int w = 9;
  end
  for (genvar i = 0; i < 2; i++) begin : g
    if (1) begin : s
      int v = i + 5;
    end
    child u();
  end
  initial begin
    g[0].u.show_s();
    g[1].u.show_s();
    g[0].u.show_k();
  end
endmodule
