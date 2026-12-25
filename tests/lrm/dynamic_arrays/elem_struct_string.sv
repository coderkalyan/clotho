// 7.5.1, Table 6-7, 7.2: new[] gives structure elements an empty string member, which is
// then written alone or with the whole element.
module test;
  typedef struct {
    int id;
    string name;
  } rec_t;
  rec_t d[];
  initial begin
    d = new[2];
    $display("new %0d [%s]", d[0].id, d[0].name);
    d[0] = '{9, "nine"};
    d[1].name = "second";
    $display("d[0] %0d %s", d[0].id, d[0].name);
    $display("d[1] %0d %s", d[1].id, d[1].name);
    d = new[2];
    $display("new again %0d [%s] [%s]", d[0].id, d[0].name, d[1].name);
    d.delete();
    $display("deleted %0d", d.size());
  end
endmodule
