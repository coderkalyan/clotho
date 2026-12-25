// A property may follow a select on the result (7.12, 13.4.1).
module top;
  typedef struct {
    string name;
    int age;
  } person_t;
  person_t q[$] = '{'{"ann", 30}, '{"bob", 41}};
  initial $display("%s", q.find_first(x) with (x.age > 35)[0].name);
endmodule
