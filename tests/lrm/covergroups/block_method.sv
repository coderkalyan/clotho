// A block event can name a class method, whichever object it is called on.
module top;
  bit [1:0] x;
  class C;
    function void go();
      x = 2;
      x = 3;
    endfunction
  endclass
  covergroup cg @@(begin C::go or end C::go);
    is1_twice: coverpoint x { option.at_least = 2; bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
    is3_twice: coverpoint x { option.at_least = 2; bins b = {3}; }
  endgroup
  cg c = new;
  C p, q;
  initial begin
    p = new;
    q = new;
    x = 1;
    p.go();
    x = 1;
    q.go();
    $display("1 twice=%0.0f", c.is1_twice.get_inst_coverage());
    $display("2=%0.0f", c.is2.get_inst_coverage());
    $display("3 twice=%0.0f", c.is3_twice.get_inst_coverage());
  end
endmodule
