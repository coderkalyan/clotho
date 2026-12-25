// The with expression may select a member; the whole structure is returned (7.12.1).
module top;
  typedef struct {
    string name;
    int age;
  } person_t;
  person_t q[$] = '{'{"ann", 41}, '{"bob", 30}, '{"cy", 52}};
  person_t r[$];
  initial begin
    r = q.find_last(x) with (x.age < 50);
    $display("last %s %0d", r[0].name, r[0].age);
  end
endmodule
