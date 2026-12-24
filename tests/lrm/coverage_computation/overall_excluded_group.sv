// 19.11 a): a covergroup with a zero denominator does not contribute to $get_coverage: one
// without items, one whose items have weight 0, one whose instances have weight 0.
// The other types give (50 + 75 + 50) / 3. Counting an excluded type gives instead, as 0
// or as 100: no items 25.00 or 82.14, item weight 0 35.00 or 75.00, instance weight 0
// 43.75 or 68.75. Using the weight of an instance for its type gives 65.00, and that of a
// coverpoint's type_option 66.67.
module t;
  int v;
  covergroup c_point_type_weight;
    p: coverpoint v { type_option.weight = 3; bins b = {0}; }
    q: coverpoint v { bins b = {9}; }
  endgroup
  covergroup c_inst_weight;
    option.weight = 3;
    p: coverpoint v { bins b[] = {[0:3]}; }
  endgroup
  covergroup c_default;
    p: coverpoint v { bins b[] = {[0:1]}; }
  endgroup
  covergroup c_no_items;
    type_option.weight = 4;
  endgroup
  covergroup c_item_weight_0;
    type_option.weight = 2;
    p: coverpoint v { option.weight = 0; bins b = {0}; }
  endgroup
  covergroup c_inst_weight_0;
    option.weight = 0;
    p: coverpoint v { bins b = {0}; }
  endgroup
  c_point_type_weight g1 = new;
  c_inst_weight g2 = new;
  c_default g3 = new;
  c_no_items g4 = new;
  c_item_weight_0 g5 = new;
  c_inst_weight_0 g6 = new;
  initial begin
    g1.sample();
    g3.sample();
    g5.sample();
    for (int i = 0; i < 3; i++) begin
      v = i;
      g2.sample();
    end
    $display("types %0.2f %0.2f %0.2f", c_point_type_weight::get_coverage(),
             c_inst_weight::get_coverage(), c_default::get_coverage());
    $display("overall %0.2f", $get_coverage());
  end
endmodule
