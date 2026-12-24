// Table 19-3: a covergroup's type_option.weight, not its option.weight, is its weight in
// the overall coverage of all types, also when assigned during the run (19.7.1). Only
// full is covered.
module t;
  bit x;
  covergroup full;
    option.weight = 1;
    type_option.weight = 3;
    a: coverpoint x { bins z = {0}; }
  endgroup
  covergroup none;
    option.weight = 3;
    type_option.weight = 1;
    a: coverpoint x { bins z = {0}; }
  endgroup
  full f;
  none n;
  initial begin
    f = new;
    n = new;
    x = 0;
    f.sample();
    $display("weights 3 and 1: %0.2f", $get_coverage());
    none::type_option.weight = 3;
    $display("weights 3 and 3: %0.2f", $get_coverage());
    none::type_option.weight = 0;
    $display("weights 3 and 0: %0.2f", $get_coverage());
  end
endmodule
