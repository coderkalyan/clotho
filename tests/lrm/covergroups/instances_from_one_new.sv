// One new expression executed several times creates several instances, each
// with the arguments of its own execution.
module top;
  int x;
  covergroup cg (int id);
    hit: coverpoint (x == id) { bins yes = {1}; }
  endgroup
  cg arr [3];
  initial begin
    foreach (arr[i]) arr[i] = new(i);
    x = 1;
    foreach (arr[i]) arr[i].sample();
    foreach (arr[i]) $display("%0d: %0.0f", i, arr[i].hit.get_inst_coverage());
  end
endmodule
