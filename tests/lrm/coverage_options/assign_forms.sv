// 19.7, 19.10: an option is an ordinary int member, so it may be assigned by an assignment
// operator and as an output argument.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x { bins z = {0}; }
    b: coverpoint x { bins o = {1}; }
  endgroup
  cg g;
  function automatic void put(output int v);
    v = 60;
  endfunction
  initial begin
    g = new;
    x = 0;
    g.sample();
    g.a.option.weight += 2;
    $display("weight += 2: %0.2f", g.get_inst_coverage());
    put(g.option.goal);
    $display("output argument: goal=%0d", g.option.goal);
  end
endmodule
