// 19.9, 19.11.3: $get_coverage takes the merged coverage of a type with merge_instances.
module t;
  int v;
  covergroup ca;
    type_option.merge_instances = 1;
    cp: coverpoint v { bins b[] = {[0:1]}; }
  endgroup
  covergroup cb;
    cp: coverpoint v { bins b[] = {[0:1]}; }
  endgroup
  ca a1 = new;
  ca a2 = new;
  cb b1 = new;
  initial begin
    v = 0;
    a1.sample();
    v = 1;
    a2.sample();
    $display("%0.2f", $get_coverage());
  end
endmodule
