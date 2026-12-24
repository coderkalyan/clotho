// 19.11, 19.11.3: the average over the instances of a type that has none has a zero
// denominator, so its coverage is 0.0 and it does not contribute to $get_coverage.
module t;
  int v;
  covergroup ca;
    cp: coverpoint v { bins b = {0}; }
  endgroup
  covergroup cb;
    cp: coverpoint v { bins b = {0}; }
  endgroup
  ca a = new;
  initial begin
    a.sample();
    $display("type without instances %0.2f", cb::get_coverage());
    $display("overall %0.2f", $get_coverage());
  end
endmodule
