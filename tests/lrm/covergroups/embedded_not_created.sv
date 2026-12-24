// Without an assignment of new in the constructor the embedded covergroup is
// not created: the design has no covergroup instances, so $get_coverage
// returns 100 (19.11).
module top;
  class C;
    bit clk;
    bit x;
    covergroup cg @(posedge clk);
      one: coverpoint x { bins b = {1}; }
    endgroup
    function new();
    endfunction
  endclass
  C o;
  initial begin
    o = new;
    #1 o.clk = 1;
    #1 $display("%0.0f", $get_coverage());
  end
endmodule
