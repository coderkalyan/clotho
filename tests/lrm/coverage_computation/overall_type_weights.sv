// 19.9, 19.7.1 (Table 19-3), 19.11.3: $get_coverage averages covergroup types by
// type_option.weight; option.weight acts only within the coverage of each type.
module t;
  int v;
  covergroup ca (int w);
    option.weight = w;
    type_option.weight = 1;
    cp: coverpoint v { bins b = {0}; }
  endgroup
  covergroup cb (int w);
    option.weight = w;
    type_option.weight = 3;
    cp: coverpoint v { bins b = {0}; }
  endgroup
  ca a1 = new(3);
  ca a2 = new(1);
  cb b1 = new(5);
  initial begin
    a1.sample();
    $display("ca %0.2f cb %0.2f", ca::get_coverage(), cb::get_coverage());
    $display("overall %0.2f", $get_coverage());
  end
endmodule
