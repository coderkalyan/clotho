// Leaving a block or subroutine by return, break or continue triggers its end
// event once. A return from a nested block triggers the inner end first.
module top;
  bit [1:0] x;
  int i;
  int first;
  function void f(bit early);
    x = 1;
    if (early) return;
    x = 2;
  endfunction
  function void g(bit early);
    begin : inner
      x = 1;
      if (early) return;
      x = 2;
    end
    x = 3;
  endfunction
  function bit note(int who);
    if (first == 0) first = who;
    return 1;
  endfunction
  covergroup end_f @@(end f);
    is1: coverpoint x { bins b = {1}; }
    twice: coverpoint x { option.at_least = 2; bins b = {1}; }
    others: coverpoint x { bins b = {0, 2, 3}; }
  endgroup
  covergroup end_body @@(end top.body);
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
    twice1: coverpoint x { option.at_least = 2; bins b = {1}; }
    twice2: coverpoint x { option.at_least = 2; bins b = {2}; }
    others: coverpoint x { bins b = {0, 3}; }
  endgroup
  covergroup end_inner @@(end top.g.inner);
    once: coverpoint note(1) { bins b = {1}; }
    twice: coverpoint x { option.at_least = 2; bins b = {1}; }
  endgroup
  covergroup end_g @@(end g);
    once: coverpoint note(2) { bins b = {1}; }
    twice: coverpoint x { option.at_least = 2; bins b = {1}; }
  endgroup
  end_f cf = new;
  end_body cb = new;
  end_inner ci = new;
  end_g cg = new;
  initial begin
    f(1);
    x = 3;
    $display("return: once=%0.0f twice=%0.0f others=%0.0f", cf.is1.get_inst_coverage(),
             cf.twice.get_inst_coverage(), cf.others.get_inst_coverage());
    for (i = 1; i <= 3; i++) begin : body
      x = i;
      if (i == 1) continue;
      if (i == 2) break;
      x = 0;
    end
    x = 3;
    $display("continue: once=%0.0f twice=%0.0f", cb.is1.get_inst_coverage(),
             cb.twice1.get_inst_coverage());
    $display("break: once=%0.0f twice=%0.0f", cb.is2.get_inst_coverage(),
             cb.twice2.get_inst_coverage());
    $display("loop others=%0.0f", cb.others.get_inst_coverage());
    g(1);
    $display("nested, inner: once=%0.0f twice=%0.0f", ci.once.get_inst_coverage(),
             ci.twice.get_inst_coverage());
    $display("nested, function: once=%0.0f twice=%0.0f", cg.once.get_inst_coverage(),
             cg.twice.get_inst_coverage());
    $display("nested, inner first=%b", first == 1);
  end
endmodule
