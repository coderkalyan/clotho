module top;
  typedef struct {
    int id;
    string name;
  } rec_t;
  rec_t one;
  rec_t more [1];
  rec_t all_recs [$];
  initial begin
    one.id = 1;
    one.name = "one";
    more[0].id = 2;
    more[0].name = "two";
    all_recs = {one, more};
    $display("size %0d", all_recs.size());
    $display("%0d %s", all_recs[0].id, all_recs[0].name);
    $display("%0d %s", all_recs[1].id, all_recs[1].name);
    $finish;
  end
endmodule
