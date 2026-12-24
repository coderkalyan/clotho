// Table 19-3, 19.7.1: merge_instances selects average or union, and may be assigned after
// the instances have sampled, whether the definition sets it or not. Once it is 0 the
// instances' own coverage includes what they sampled while merged, although
// option.get_inst_coverage is 0.
module t;
  bit x;
  covergroup unset;
    a: coverpoint x { bins z = {0}; bins o = {1}; }
  endgroup
  covergroup merged;
    type_option.merge_instances = 1;
    a: coverpoint x { bins z = {0}; bins o = {1}; }
  endgroup
  unset u1, u2;
  merged m1, m2;
  initial begin
    u1 = new;
    u2 = new;
    m1 = new;
    m2 = new;
    x = 0;
    u1.sample();
    m1.sample();
    m2.sample();
    x = 1;
    u2.sample();
    m2.sample();
    $display("unset: average %0.2f", unset::get_coverage());
    unset::type_option.merge_instances = 1;
    $display("unset, assigned 1: union %0.2f", unset::get_coverage());
    $display("defined as 1: union %0.2f", merged::get_coverage());
    merged::type_option.merge_instances = 0;
    $display("defined as 1, assigned 0: average %0.2f", merged::get_coverage());
    $display("defined as 1, assigned 0: first instance %0.2f", m1.get_inst_coverage());
  end
endmodule
