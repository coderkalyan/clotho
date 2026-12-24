// For a named fork-join, begin samples before any of its statements starts,
// and end when the last of them has finished (9.3.3).
module top;
  bit [2:0] x;
  covergroup at_begin @@(begin top.f);
    is1: coverpoint x { bins b = {1}; }
    others: coverpoint x { bins b = {0, 2, 3, 4}; }
  endgroup
  covergroup at_end @@(end top.f);
    is3: coverpoint x { bins b = {3}; }
    others: coverpoint x { bins b = {0, 1, 2, 4}; }
  endgroup
  at_begin b = new;
  at_end e = new;
  initial begin
    x = 1;
    fork : f
      x = 2;
      #5 x = 3;
    join
    x = 4;
    #1;
    $display("begin: 1=%0.0f others=%0.0f", b.is1.get_inst_coverage(), b.others.get_inst_coverage());
    $display("end: 3=%0.0f others=%0.0f", e.is3.get_inst_coverage(), e.others.get_inst_coverage());
  end
endmodule
