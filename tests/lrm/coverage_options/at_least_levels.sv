// 19.7: at_least of the covergroup governs the coverpoints that set none; a coverpoint may
// set its own, here the value that is also the option's default.
module t;
  bit x;
  covergroup cg;
    option.at_least = 2;
    a: coverpoint x { bins z = {0}; }
    b: coverpoint x { option.at_least = 1; bins z = {0}; }
  endgroup
  cg g;
  initial begin
    g = new;
    for (int hits = 1; hits <= 2; hits++) begin
      g.sample();
      $display("hits=%0d: inherited %0.2f, own %0.2f", hits,
               g.a.get_inst_coverage(), g.b.get_inst_coverage());
    end
  end
endmodule
